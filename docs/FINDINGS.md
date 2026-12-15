# Findings

One entry per spike. Questions and pass marks come from
[the plan](PLAN.md).

The spikes' code and captures were removed on 2026-12-15, on the user's
word, and taken out of the history too. This page is what is left of them.
The paths below were relative to the old `spikes/` folder. Three captures
the tests read are kept in `core/tests/data/`: `take1.jsonl`,
`headset-stream.olv` (spike 5) and `run3.jsonl` (spike 4).

| # | Spike | Status | Result |
|---|---|---|---|
| 1 | Extra camera | Pass | Clean premultiplied alpha. 72 fps held at 1080p 30 fps; more late frames in a heavy scene |
| 2 | QR pose | Fail | Decoding is fast and reliable; the 3D pose is not. Tilt noise over 1 degree, 41% of readings at the wrong distance |
| 3 | Phone pose stream | Partial | Alignment works and repeats in a lit room: about 4 mm fit error, box within 1 to 2 cm of the phone. After pairing the phone drifts 5 to 14 cm within five minutes of being carried around, and neither a scale term nor the walls correct it |
| 4 | First picture | Partial | The phone shows and records its back camera view with the headset's content drawn in, at 10 pictures a second. Pairing takes 5 s with the phone held still. On a tripod the content moved by at most 1 cm at 2.5 m in 82 s and stayed on its spots when the phone was moved. Still open: a full five minute take, and the lag of hand-held content |
| 5 | Hardware encode | Pass | The headset's hardware encoder takes the extra view with its alpha at 1440 by 2160, 30 fps, and the app holds 72 fps, also in a heavy scene (late frames go from about 1 to about 2.5 a second there). In a real take the phone drew and recorded 30 pictures a second at 1080 by 1440, and the content stays on a fast-moving hand frame for frame |

## Gate

The C++ core starts when all five pass, or when a fallback has been chosen and
proven. Decision, 2026-12-06: go, for the still mode. Where a spike did not
pass as written, the design changed; the table is in
[the plan](PLAN.md), under the gate.

## Notes

Add a section per spike below as each one finishes: date, device and OS
versions, what was measured, the numbers, and what it means for the design.

### Spike 1: extra camera

#### Alpha (2026-12-03, editor only)

Setup: Unity 6000.5.2f1, URP 17.5.0, linear colour space, macOS editor on Metal.
Extra camera: non-stereo, clear colour (0, 0, 0, 0), post-processing off,
1920x1080 `R8G8B8A8_SRGB` target with 4x MSAA.

| Content | Captured RGBA | Reading |
|---|---|---|
| Empty background | 0, 0, 0, 0 | Fully transparent; no pixel with alpha 0 carries colour |
| Opaque unlit green | 0, 255, 0, 255 | Exact |
| Unlit red at 50% alpha | 188, 0, 0, 128 | Alpha exact; colour is premultiplied |
| UI panel, white at 50% alpha | 188, 188, 188, 128 | Alpha exact; colour is premultiplied |
| Soft particles, UI text | Partial alpha at edges | Smooth, no fringes |

Ground truth test: the same view rendered directly onto a grey background,
compared per pixel with the transparent capture composited over that grey.

| Capture read as | Max difference (of 255) | Pixels off by more than 4 |
|---|---|---|
| Premultiplied alpha | 4 | 0 of 2,073,600 |
| Straight alpha | 46 | 36,471 |

What it means:

- A second camera with a transparent clear colour gives a correct alpha channel
  for URP's stock opaque, transparent, particle and UI shaders. No shader or
  project changes were needed.
- **The layer is premultiplied alpha.** The compositor must use
  `colour + background * (1 - alpha)`, in linear light. Treating it as straight
  alpha darkens every soft edge.
- URP's stock transparent materials already blend alpha separately
  (`One, OneMinusSrcAlpha`), which is why alpha comes out exact.

Not covered: custom shaders that write their own alpha, post-processing on the
extra camera (URP's alpha output for post-processing is off by default), the
built-in render pipeline, and passthrough-specific materials.

Repeated on the headset (2026-12-04, Quest 3, Vulkan): the same four samples
read back identical values, and no pixel with alpha 0 carries colour.

Images: `01-extra-camera/Captures/` (`device-rgba.png` is the headset capture).

#### Cost on Quest 3 (2026-12-04)

Setup: Quest 3 on system software v210 (Android 14), Vulkan, 72 Hz display,
CPU/GPU level left to the system. Extra camera at 1920x1080 with 4x MSAA, 30
renders a second. The headset sat on a desk with the wear sensor overridden, so
the head did not move. Each phase lasts 10 seconds; numbers are means over three
cycles, with the first and last second of each phase left out.

Two scenes: the light test row, and the same row plus 1,000 lit spheres (1,000
draw calls, about 770,000 triangles) seen by both the eyes and the extra camera.
The heavy scene alone uses about 10 ms of GPU time per frame, out of 13.9 ms.

| Scene | Extra camera | App fps | Frame time p95 / p99 | GPU use | CPU use | Late frames |
|---|---|---|---|---|---|---|
| Light | Off | 72 | 14.5 / 14.9 ms | 19% | 12% | About 0.2 a second |
| Light | On, 30 fps | 72 | 15.0 / 15.4 ms | 16% | 13% | None |
| Heavy | Off | 72 | 14.4 / 15.0 ms | 76% | 19% | About 1 a second (1%) |
| Heavy | On, 30 fps | 72 | 15.6 / 16.6 ms | 83% | 23% | About 3.5 a second (5%) |

Late frames are the compositor's `Stale` count: frames that missed their display
refresh and were shown again. The heavy scene's baseline was read from cycles two
and three, because the first one includes the hitch of the spheres appearing.

Variants in the heavy scene, extra camera on, one clean cycle each:

| Variant | GPU use | Late frames |
|---|---|---|
| 1080p, no MSAA | 82% | About 1.9 a second |
| 720p, 4x MSAA | 83% | About 3.1 a second |
| 1080p, 4x MSAA, 24 fps | 82% | About 3.3 a second |

What it means:

- Pass. The app holds 72 fps in both scenes while the extra camera renders 1080p
  at 30 fps. In a light scene the cost is too small to measure.
- In a scene already near its frame budget, the extra camera costs about 7 points
  of GPU and 4 points of CPU, and the share of late frames goes from about 1% to
  about 5%. That would be visible as occasional judder in the headset.
- Output resolution barely matters here: 720p costs the same as 1080p. The cost
  follows the scene's draw calls and geometry, not the pixel count. Lowering the
  output size is not the lever; drawing less in the extra view is.
- So the plugin needs a way to shed load, not just a resolution setting: a lower
  rate, a culling mask or simpler level of detail for the extra view, and
  backing off automatically when the app starts missing frames.
- 30 does not divide 72, so the extra view lands on every second or third frame.
  Capture timestamps must come from the frame that was rendered, not from an
  assumed fixed interval.

Not covered: a worn headset with a moving head, 90 and 120 Hz, passthrough on,
fill-heavy scenes (large transparent surfaces, post-processing), and the cost of
encoding (spike 5). The variants were single runs, so small differences between
them are noise.

#### Setup notes

- The Meta project setup tool paired Unity 6000.5 with package versions for
  Unity 6.0, which failed to compile. Fixed by setting the versions bundled with
  6000.5 in `Packages/manifest.json`.
- The tool installs URP but does not assign a pipeline asset, and saves no scene.
  `SpikeSetup.Prepare` does both.
- Meta's docs note that many apps use Unity's XR Origin instead of
  `OVRCameraRig`, so the plugin should not depend on `OVRManager` being present.

### Spike 2: QR pose (2026-12-04)

Setup: Quest 3 on system software v210, Meta XR Core SDK and MR Utility Kit 209,
QR detection through `MRUKTrackable`. iPhone 15 Pro showing a 37 by 37 module QR
(65 character payload) at 40, 50 and 56 mm wide, held in the hand at 35 to 60 cm
and moved slowly. 95 readings over 89 seconds.

The run did not follow the planned method (phone lying still), so there is no
fixed true pose to compare against. Stability is judged from pairs of readings
less than 0.7 seconds apart.

| Measure | Result |
|---|---|
| Finding and decoding the code | Fast, payload always correct |
| Time between readings | 0.5 s |
| Readings with the right size | 58%. Size error 0.04 mm median, 0.23 mm worst |
| Readings with a wrong size | 41%. All report exactly 100 mm, and sit about twice as far away as the phone really is (1.9x median) |
| Position change between readings, right size | 2.2 mm median |
| Tilt change between readings, right size | 1.3 degrees median, single readings off by 5 degrees |
| Tilt change between readings, wrong size | 12 degrees median |

One reading returned a position that was not a number.

What it means:

- Fail against the pass mark. Position is within 1 cm when the size is right,
  but tilt is not within 1 degree, and 1.3 degrees already moves content 4.5 cm
  at 2 m. A single reading cannot set the alignment.
- The runtime seems to fall back to an assumed 100 mm code when it cannot
  measure the real size, which puts the code at the wrong distance. These
  readings are easy to reject if the phone states the true size of its code in
  the payload: accept a reading only if the reported size matches.
- The QR is still the right way to pair: the address and session key arrive
  fast and correctly. It should carry the data, not the alignment.
- The weak part is the orientation of a small flat marker, which is a limit of
  the geometry, not of this SDK. Any alignment should take orientation from
  somewhere else: both devices already agree on gravity, which leaves only the
  heading and the offset to find.

Not covered: the phone lying still (best case), larger printed codes, lighting
and screen glare, and absolute accuracy against a measured position.

Logs: `02-qr-pose/Captures/`.

### Spike 3: phone pose stream (2026-12-05)

Quest 3 (v210), iPhone 15 Pro (iOS 27.2.1), both on the same Wi-Fi. Four runs at
a desk, each recorded from the headset. Run 3 is the good one; runs 1, 2 and 4
each exposed a separate problem.

Method: the phone streams its ARKit camera pose over UDP. The headset matches
each QR position it measures to where the phone said it was at that moment, and
solves a turn about the vertical plus an offset. After that the box drawn on
the phone is the ARKit pose put through that fixed conversion.

| | Result | Pass mark |
|---|---|---|
| Link | 60 poses a second, 5 ms round trip, clocks stable to about 2 ms a minute | |
| Leftover error of the fit (run 3) | 3.9 mm | under 10 mm |
| Five separate fits of the same session, heading spread | 0.5 degrees | 0.3 degrees |
| The same five fits, disagreement 2 m from the pairing spot | up to 9 mm | 10 mm |
| Aligned on the first 40 s, checked for 80 s more | 12 mm off, not growing | about 10 mm |
| Box on the phone, by eye in the recording (run 3) | on the phone through spins, flat, edge-on and a walk across the room; 1 to 2 cm off at worst | about 10 mm |
| At 2 m from the headset | not measured | 10 mm |

What had to be solved to get there:

- **Lens position.** ARKit reports the lens, the headset sees the QR at the
  screen centre, 5 cm away. Without it the box swings off when the phone turns
  (run 1). Solved from the data: 47, -21, 8 mm on an iPhone 15 Pro. The phone
  now sends it.
- **Delay of QR readings.** Between 100 and 260 ms, and it differs between
  runs, so it is estimated live. Readings taken while the phone moves faster
  than 8 cm/s are dropped: at rest the error is 2.6 mm, above 15 cm/s it is
  28 mm or more.
- **Head movement.** Readings taken while the head moves are about twice as far
  off, so they are dropped too.
- **Outliers.** About a quarter of the remaining readings disagree with the
  rest by more than 8 mm and are dropped by the fit.
- **Stale ARKit map (run 2).** A phone left running with its camera covered
  drifts, then snaps back by 9 cm and 11 degrees in one frame once it recognises
  the room. Tracking is now restarted at pairing.

What it means:

- A few QR positions plus gravity do align the two devices to about a
  centimetre near the pairing spot, in a lit room. The error grows with
  distance from the pairing spot, not from the phone, at roughly 5 mm a metre.
- After pairing, everything rests on ARKit staying consistent, and nothing
  checks it. During filming the phone's screen faces away from the headset, so
  the QR cannot be used to correct it.
- ARKit does not always stay consistent. In run 4 the room was dark: ARKit fell
  to 30 frames a second, jumped by 15 cm and 6 cm, and then lost tracking. The
  box ended 10 to 15 cm from the phone. Setting the phone down also caused a
  3.6 cm jump (run 3).
- The headset's coordinates move too. In run 5 the wearer stood up and walked
  out of the boundary. The headset recentred: its origin jumped to the head and
  its forward direction turned by about 100 degrees. Every check after that was
  40 to 80 cm off, with the height still right to the millimetre. The phone
  had not jumped. Meta's documentation warns of exactly this for apps without
  a boundary and says to hold coordinates with a spatial anchor.
- Pairing in one spot is not enough for the rest of the room. In run 7 the
  headset was anchored and did not recentre. Pairing gave 3 mm at the pairing
  spot. With the phone carried 3.2 m away the error was 48 mm: 38 mm along
  the walk (the phone measured the walk 1.2% shorter than the headset did),
  23 mm sideways (0.4 degrees of heading) and 13 mm in height. A scale error
  of 1% cannot be seen while pairing, because across 30 cm it is 0.4 mm.
- A second sighting of the QR at the far spot fixes this. Replaying run 7 with
  one extra reading there and a scale in the fit leaves 1 mm at the pairing
  spot and 8 mm at the far spot.
- The phone still moves its own coordinates later. At 178 s in run 7 ARKit
  corrected its map by 12 cm in one frame, with normal tracking reported
  throughout. After that the alignment was 6 to 8 cm off everywhere, including
  at the pairing spot. In run 6, after 15 s face down on a table, the phone was
  14 cm off for 5 s and then came back to within 8 mm by itself.
- So origin-to-origin alignment holds only until the phone next corrects its
  map. Keeping the two aligned without showing the QR again needs something
  both devices can measure all the time.
- The phone's position also drifts with no jump at all. Run 8 was five minutes
  of walking the phone around a 3.7 by 4.0 m room after one pairing (fit error
  1.6 mm). Against later QR sightings the pairing was off by 66 mm at 3.3 m
  after two minutes, 62 to 95 mm at 2 m after three and a half, 143 mm at 3.5 m
  after four and a half, and 50 mm back at the pairing spot at the end.
- The headset held far better. Its room scan moved 1 to 3 cm and 0.3 degrees
  against the spatial anchor over the same five minutes.
- The walls do not work as the common reference, at least not as ARKit's
  planes (`walls.py`). Each plane wanders by 2 to 25 cm and 1.5 to 12 degrees
  in the phone's own coordinates as it grows. The planes lean 2 to 5 degrees
  from vertical, and opposite walls come out 4 degrees from parallel. An
  alignment taken from the walls alone was 87 mm off at the pairing spot,
  where the pairing itself was within 2 mm, and 135 mm off in the median over
  the session, twice as bad as doing nothing.
- A phone that stays put does hold. In run 8 the error changed by 0 to 2 mm
  over 45 s at the pairing spot and by under 4 mm over 35 s at a spot 3.3 m
  away. The error is made while the phone is carried: about 2 cm per metre.
- Decision (2026-12-05): two modes. Still (tripod or held in place): pair once
  near the filming spot, scan the QR again to re-sync. Moving: correct the
  phone's pose continuously with its depth sensor, its camera and the
  headset's data; to be worked out in a later spike. Back camera only in both.
- The live re-sync added for run 8 has a fault: it rejects a far sighting whose
  height is more than 8 mm off and then corrects only locally. It is not the
  product behaviour, so it was left as it is.
- The app also needs a warning when the phone cannot track.

Not covered: accuracy at 2 m, the controller-touch reference, pairing five
times in one session, and whether the misalignment seen while the head turns is
only passthrough lag.

Logs: `03-phone-pose/Captures/`.

### Spike 4: first picture (2026-12-05)

Quest 3 and iPhone 15 Pro, same room as spike 3. Run 1: one pairing, then
146 s of picture.

- It works end to end. The headset renders its content from the phone's pose
  with the phone's lens figures, at 640 by 480 with alpha, and sends it over
  TCP. The phone draws each frame over the camera image with the same
  timestamp, shows it and writes it to a video file.
- 1459 frames in 146 s (10 a second, as set), none dropped. 27 to 193 kB a
  frame with empty pixels skipped, 75 kB median.
- By eye the content sits on the real things: the room's wall and ceiling
  corners, the window, the table edge, the picture on the wall, the rings on
  the headset and the ball on the wrist. The picture's outline is a few
  centimetres off; whether that is the alignment or the room scan is not known.
- The phone was not left still. It was carried 8.7 m, up to 1.3 m from the
  pairing spot, and the content stayed on its spots throughout. Tracking was
  reported normal the whole time and the phone's map did not restart.
- The wearer saw the cyan box (the phone's position, drawn in the headset) away
  from the phone while the picture looked right. A position error of a few
  centimetres shifts content 2 m away by only 1 to 2% of the picture's width,
  but is the whole mismatch when looking at the phone itself from 40 cm. Not
  measured in this run: no QR was shown after pairing.
- Pairing took 105 s, far too long. Only 43 of 168 QR readings were used, and
  the heading moved from -11.9 to -6.5 degrees while points came in.
- Matching by timestamp works: the video has 1461 frames for the 1459 the
  headset counted as sent.

Run 2, pairing only. It took 68 s although the fit was 1.4 mm. The cause: the
heading from positions is wrong by about the fit error divided by how far the
points spread sideways across the headset's view. The phone had been moved
towards and away from the headset, 1 to 7 cm sideways, which does not help.
Height differences do not help either. The earlier rule counted spread in any
direction, so it kept waiting.

Pairing was changed after run 2. The phone is held still. The heading comes
from the QR's orientation against the phone's own orientation, as the middle
value of at least six readings whose tilt (the part of the QR orientation
error that can be seen) is under 2 degrees. Positions are still used instead
when the phone happened to move sideways enough to make them the better
source. This drops the spike 2 advice not to use the QR's orientation. In the
seven earlier logs this heading was 0.1 to 1.7 degrees from the position
heading. 1 degree is 4 to 5 cm at 2.5 m.

Run 3 (2026-12-06), phone on a tripod, 3 minutes of picture after pairing.

- Pairing took 4.9 s from reading the link to locked, heading from the QR's
  orientation. The phone was then carried 0.8 m to the tripod and the QR shown
  again: it was 1.4 cm from where the first pairing put it. The second
  pairing, at the tripod, took 5 s and gave a heading 0.13 degrees from the
  first.
- Standing still, the phone's reported pose wandered by at most 5 mm and
  0.2 degrees. That moves content 2.5 m away by at most 1.1 cm, 3 of the
  picture's 720 pixels. Three still stretches of 43, 82 and 21 s
  (`still.py`); two frames 40 s apart show no shift by eye.
- Between the stretches the phone was moved 21 cm and turned 12 degrees, then
  turned back 10 degrees. The shelf's outline, 1.5 m away, sits about 2 cm
  from the real shelf, the same from all three positions. Frames taken while
  the phone was moving show the outlines and the head rings still on their
  spots: no swim.
- The rings sit on the headset and the ball on the wrist, within a few
  centimetres by eye.
- The poster's outline is off sideways by about a quarter of the poster's
  width, the other way from the shelf's small offset, so it is not a heading
  error. The poster stands on a radiator and leans on the wall. Scan or
  placement, not separated.
- 2306 frames, none dropped, 49 to 188 kB each, 86 kB median.

Against the pass marks: within 2 cm and no swim hold for this run, but the
longest still stretch was 82 s, not five minutes. How far the ball is behind a
fast hand is not measured. How right the quick heading is was not checked
against anything in run 3 itself: both pairings used the same method.

Open test, to do at some point: one pairing, then five minutes of walking the
phone around the whole room, with the QR shown to the headset again at the end
so the log has the error. Run 1 held for 2.5 minutes within 1.3 m of the
pairing spot. Spike 3 saw 5 to 14 cm of drift and a 12 cm map jump on longer
walks, measured at the phone; what that does to the picture is not known. The
phone app now shows a warning when its tracking jumps during a take.

Logs, stills, contact sheets and crops: `04-first-picture/Captures/`.

### Spike 5: hardware encode (2026-12-06)

The picture path of spike 4 with real video. The headset packs the extra view
into one frame twice its height, colour on top and alpha below as grey, and
encodes it with MediaCodec. The phone decodes with VideoToolbox and draws
colour + camera x (1 - alpha) in linear light.

#### Cost on Quest 3

Setup as in spike 1: system software v210, Vulkan, 72 Hz, headset on a desk
with the wear sensor overridden, paired to `fake_phone.py` on a Mac over
Wi-Fi. Extra view 1440 by 1080 with 4x MSAA, packed to 1440 by 2160, 30 fps,
12 Mbit/s limit. Ten second phases; means of two cycles, first and last second
of a phase left out. The heavy scene adds 1,000 lit spheres, drawn by the eyes
and by the extra view.

HEVC (`c2.qti.hevc.encoder`, hardware), two runs:

| Scene | Extra view | App fps | Frame time p95 / p99 | GPU use | CPU use | Late frames |
|---|---|---|---|---|---|---|
| Plain | Off | 72 | 14.6 / 15.1 ms | 26% | 14% | About 0.1 a second |
| Plain | Rendered only | 72 | 15.0 / 15.4 ms | 24% | 15% | None |
| Plain | Rendered and encoded | 72 | 16.1 / 16.5 ms | 27% | 24% | None |
| Heavy | Off | 72 | 14.8 / 16.4 ms | 82% | 25% | 0.6 to 1.1 a second |
| Heavy | Rendered only | 72 | 16.0 / 16.5 ms | 85% | 29% | 0.2 to 0.3 a second |
| Heavy | Rendered and encoded | 72 | 16.1 / 16.5 ms | 88% | 40% | 2.1 to 2.6 a second (3%) |

Variants, heavy scene, rendered and encoded:

| Variant | App fps | GPU use | CPU use | Late frames |
|---|---|---|---|---|
| H.264 (`c2.qti.avc.encoder`) | 72 | 88% | 40% | 2.4 a second |
| HEVC, 1920 by 1080 (packed 1920 by 2160) | 71.2 | 88% | 40% | 4.0 a second |

Per frame: 27 ms from asking for the readback to having the pixels (40 ms in
the heavy scene), 3.2 ms to copy them into the encoder on a side thread, 7 to
11 ms in the encoder. No frame was refused by the encoder or lost on the way.
Almost empty frames (the plain scene) come to about 1 Mbit/s, the wall of
spheres to 7.5 to 9 Mbit/s.

In a normal run against the stand-in, a frame was at the Mac 62 ms after the
pose it was rendered from (median; 120 to 190 ms at worst each second). That
covers rendering, readback, encoding and Wi-Fi.

What it means:

- Pass on cost. The app holds its frame rate while the extra view is rendered,
  read back and encoded at 30 fps, with alpha, at the phone camera's shape.
- The encoder itself is nearly free for the app. What costs is the readback
  path: about 10 to 15 points of CPU and 3 points of GPU, and in a scene
  already near its budget the late frames go from about 1 to about 2.5 a
  second. A product would hand the GPU image to the encoder without the copy,
  which removes most of that; this spike did not build it.
- H.264 and HEVC cost the same. HEVC is the default because it is smaller.
- The packed frame came out the right way up and in the right colours on the
  first run (`Captures/packed-frames.jpg`): the encoder wants rows of 1536
  bytes for a 1440 wide frame, which the code reads from the encoder instead
  of assuming.
- Poses arrive in bursts over Wi-Fi when the headset is not sending much
  itself. Rendering only the newest pose then gives 16 to 26 frames a second
  instead of 30. To be looked at in the real take.

#### Phone side

Checked with a test video from ffmpeg sent by `fake_headset.py` (iPhone 15
Pro):

- Both HEVC and H.264 at 1440 by 2160 decode, on the phone and on a Mac
  (`mac_check/`): 60 of 60 frames, none failed. The headset's own stream also
  decodes there: 925 of 925.
- The compositing is right to 1 part in 255 on a plain background, and a half
  see-through area shows the camera through it.
- 361 frames sent in 12 s, 356 in the phone's video file: 30 a second at
  1080 by 1440, against 10 a second at 720 by 960 in spike 4.

#### Real take (2026-12-06)

Headset worn, phone handheld and moved between several spots, 186 s after one
pairing, then the QR shown again at the last spot.

- 30 frames a second end to end: the headset encoded 29.9 a second on average
  (none lost or refused), the phone's video has 5565 frames for 186.3 s. The
  bursts of poses seen with the stand-in did not cost frames here.
- The stream ran at the 12 Mbit/s limit; readback 27 ms, encoder 7 ms a frame.
- Content does not lag the camera image. In eight consecutive frames of a
  fast hand raise the ball stays on the wrist in each, blurred ones included
  (`Captures/take1-hand-raise.jpg`). Rings, cubes and room outlines sit as in
  spike 4, now sharp at 1080 by 1440.
- No tracking jump on the phone during the take.
- The re-scan: 2.05 m from the pairing spot, 3 minutes after pairing, the QR
  was 4.7 cm from where the pairing put it (22, -10 and 41 mm). The new
  pairing's heading is 0.94 degrees from the first. That much heading over
  2.05 m is 34 mm, almost all along the direction of the largest part. So
  most of the error is the quick heading, about 1 degree, growing by about
  1.7 cm for each metre the phone is carried from the pairing spot; some
  2.5 cm is left for drift.
- Pairing took 7.5 s. The first heading was the middle of 12 readings spread
  over 1.5 degrees, the second of 6 spread over 0.5.
- Content behind the wearer is drawn in front of them: there is no depth
  yet. That is the depth half of the packed frame in the plan.

A bug in the app's log (the `handMs` field written as `F2`) is fixed in the
source. In `take1.jsonl` that field is set to 0 so the file can be read.

Logs and pictures: `05-hardware-encode/Captures/` (`bench.py <log>` prints
the tables).

### Spike 6: coming back after a restart (2026-12-15)

Question: when either app is killed and started again, can it find the
same room it paired in, so the alignment still fits without a new scan?
Marks were written in `06-restart/README.md` before the runs. Both devices
sat still between runs; nobody wore the headset.

#### Phone: a saved ARKit map

The app saves its map (`ARWorldMap`) every 5 s and starts with it.

- **Saving: passes.** 32 saves: 41 ms at most to get the map, 9 ms to write
  it, 1.3 to 3.5 MB. ARKit held 59 to 60 frames a second throughout.
- **Coming back: passes.** 5 of 5 restarts found the map, 1.84 to 1.97 s from
  start to tracking `normal` (through `relocalizing`).
- **Position: passes only after settling.** At the first `normal` the camera
  was 3.1 to 4.5 cm from where it was, always the same way. By 5 s later it
  was 0.1 to 1.0 cm from the first run's pose and stayed there for 20 s.
  The error does not add up over restarts: each was judged against the
  first run.
- **Heading: 2 of 4 within 0.5 degrees.** Two restarts settled at 0.0
  degrees, two at -0.7 to -0.8 degrees (2.8 cm at 2 m). That is inside the
  spread of one pairing against another (0.1 to 1.7 degrees, spike 4).
- One restart could not save its map ("insufficient features") although
  ARKit said `mapped`. An app must keep the last good map when a save fails.
- A phone that is moved before the app comes back was not tested.

#### Headset: a saved spatial anchor

The app saves its room anchor (`SaveAnchorAsync`, SDK 210) and on start
loads and localises it (`LoadUnboundAnchorsAsync`, `LocalizeAsync`).

- **Passes every mark.** 5 of 5 restarts: loaded in 61 to 82 ms, localised in
  12 to 22 ms. The head, which did not move, was 0.4 to 0.55 cm and 0.35 to
  0.43 degrees from its pose in the first run, in the anchor's frame, the
  same from the first tick to 20 s.
- **The app's own tracking space does not come back.** In it, the same head
  was 83 cm and 1.2 degrees away after each restart. Without the anchor a
  restart loses the alignment.
- Saving took 79 ms. Not tested: a reboot of the headset, another room in
  between, or a headset moved while the app was away.

Logs: `06-restart/Captures/` (`analyse.py phone-runs.jsonl B688CEB3`).

#### What it means for step 7

A restart of either app can bring back the alignment without a scan, if each
side keeps its room reference (phone: the map; headset: the anchor) and the
alignment relative to it. The phone must wait for ARKit to settle after
`normal` before using the alignment again. Until then the user's proposal
(2026-12-15): show the camera only, with a loading mark, and the content
again once settled.
