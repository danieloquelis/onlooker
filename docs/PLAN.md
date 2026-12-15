# Onlooker: plan

## Goal

Film someone wearing an XR device with an ordinary camera and get a video that
shows the digital content in the shot, from the camera's point of view, in real
time. Open source, one tool across devices.

## Principles

1. **Plugged in, not coded in.** Installing the plugin is the whole integration.
   No scene edits, no scripts, no changes to app logic.
2. **The app renders itself.** The host engine draws the extra view, so shaders,
   particles and UI look exactly as they do in the headset. We do not build a
   renderer.
3. **Portable core.** Everything that is not engine- or OS-specific lives in one
   C++ library with a C API. Each platform gets a thin wrapper.
4. **Open protocol.** The wire format between device and camera is documented and
   versioned so anyone can add a platform.
5. **Real time first.** The composite is visible while filming and can be sent to
   a screen. Post-production quality comes later, from the same recorded layers.

## How we work

Small pieces first. Before any C++ is written, the risky parts are proven with
throwaway spikes.

- A spike answers **one question** and has a pass mark written down before it
  starts.
- Spikes are written in whatever is fastest (C# in Unity, Swift on the phone).
  No architecture, no reuse, no polish.
- Spike code lives in `spikes/` and is never promoted into the product. What
  carries forward is the answer, recorded in [FINDINGS.md](FINDINGS.md) with
  numbers. The first six spikes' code was removed on 2026-12-15, on the
  user's word, and taken out of the history; the tests keep three of their
  recordings in `core/tests/data/`.
- Each spike builds only on answers already in hand, so a failure costs one
  small piece, not the design.
- The C++ core starts only after the gate at the end of the spikes is passed.

The gate was passed on 2026-12-06 (below). The product is now being built. The
same rule still holds for anything not yet proven: depth and the moving mode
each get a spike before they get a design.

## Where things are written down

| Page | Holds |
|---|---|
| This page | The goal, what is decided, the steps and their checks |
| [DESIGN.md](DESIGN.md) | What to build, with every number the spikes measured |
| [PROTOCOL.md](PROTOCOL.md) | What the two devices say to each other |
| [DEVELOPING.md](DEVELOPING.md) | Building, running and testing, with and without the devices |
| [ALIGNMENT.md](ALIGNMENT.md) | The options considered for alignment and why this one |
| [FINDINGS.md](FINDINGS.md) | Results of each spike |

## First target

- Headset: Meta Quest 3, Unity 6 (6000.5, the newest), URP. The package
  also installs on 6000.0, the line Meta's samples use (step 8).
- Camera: iPhone 15 Pro (ARKit world tracking, LiDAR depth, person segmentation).
- Network: both on the same Wi-Fi.

## How it works

```
iPhone                                   Quest 3 (inside the developer's app)
------                                   -----------------------------------
shows QR (address + session key)  --->   plugin reads QR: connects, then matches
                                         a few QR positions to align the two
camera pose, 60 Hz, timestamped   --->   extra camera placed at that pose
                                         renders colour + alpha (depth later)
composited with the camera frame  <---   hardware-encoded video, each frame
taken nearest that moment                tagged with the moment it shows
        |
        +--> preview, recording, AirPlay / HDMI to a screen
```

The QR does two jobs at pairing, and neither is tracking.

1. **Connection.** The headset decodes the address and session key and opens a
   connection to the phone. From then on the two exchange timestamped poses.
2. **Alignment.** The headset is the source of truth: all content lives in its
   coordinate system, and the phone's poses are converted into it. Both devices
   already agree on which way is down, so the conversion has four unknowns: the
   heading (a rotation about the vertical) and a 3D offset. Each time the
   headset sees the QR it gets one matched point: where the QR is in headset
   coordinates, and where the phone says its screen is at that same moment. One
   point fixes the offset but leaves the heading free. The heading comes from
   the QR's orientation compared with the phone's own, taken as the middle
   value of several readings while the phone is held still for a few seconds.
   If the phone happens to move sideways enough, the heading from the points
   is better and is used instead.

A single reading of the QR's orientation is too noisy (spike 2). The middle
value of six or more readings, without the ones that are visibly tilted, was
0.1 to 1.7 degrees from the heading by points (spike 4). A reading is accepted
only if its reported size matches the size the phone states in the payload.
The leftover error of the fit is shown, so a bad pairing is visible.

After pairing there are two modes, decided on 2026-12-05 from spike 3.

- **Still.** The phone stands on a tripod or is held in one place. The pairing
  is used as it is. Spike 3 showed a phone that stays put holds to a few
  millimetres, and a carried phone loses about 2 cm per metre, so pairing is
  done close to where the phone will film. To re-sync, the QR is scanned again.
  This is the first release.
- **Moving.** Someone walks around with the phone. The phone's own tracking
  drifts too much for this (5 to 14 cm in five minutes), so its pose is
  corrected continuously from its depth sensor, its camera and the headset's
  data. How is not settled; it gets its own spike after the first picture.

In both modes the video comes from the phone's back camera only, and the phone
app shows that camera view with the 3D content drawn into it.

The options considered, and the plan for proving this one, are in
[ALIGNMENT.md](ALIGNMENT.md).

Pairing each virtual frame with the camera frame of the same moment is what
keeps a moving, handheld camera registered, and moving hands on their
content. The headset draws each picture for a moment and says which; the
phone lays it over the camera image taken nearest that moment, and undoes
its own turn since the pose the picture was drawn from (changed after step
6's first take; DESIGN.md, "How one frame travels"). The preview runs
slightly behind real life, which viewers do not notice: about 44 ms on the
desk, 109 ms before the change.

## Components

### `core/` (C++17, C API)

The core is what every port shares. It knows no engine and no device: one
coordinate convention (OpenXR's), and whatever depends on a headset's tracker
comes in from the adapter (DESIGN.md, "Conventions").

- Session: pairing, handshake, protocol versioning.
- Clock sync between the two devices.
- Alignment maths: phone tracking space to headset tracking space, with
  sample averaging and re-alignment.
- The layout of the packed frame: colour and alpha, later depth, in one video
  frame. The shader that fills it belongs to each engine plugin.
- Video encode and decode behind one interface, with a backend per OS
  (MediaCodec on Android, VideoToolbox on Apple).
- Transport over the local network.
- Later: marker detection from raw camera frames, for headsets with no built-in
  QR reading.

Bindings: C# (Unity), Swift (iPhone app). Later: Unreal, Kotlin.

### `plugins/unity/` (Unity package)

- Installed by Git URL in the Package Manager.
- Starts itself at launch in development builds. No prefab, no component.
- A build step adds the Android permissions it needs.
- Creates the extra camera, copies the main camera's settings, renders with a
  transparent background, hands the texture to the core.
- One settings page: on/off, resolution, frame rate, codec, bit rate, include
  in release builds.
- Headset-specific code (QR reading on Quest) is isolated in a small adapter so
  Pico and Android XR can be added without touching the rest.

### `apps/ios/` (Swift)

**Decided, 2026-12-08:** a native app on each phone. Swift and SwiftUI on the
iPhone; Kotlin and Jetpack Compose on Android, when Android comes. Not Expo or
React Native: what the app does is camera, AR tracking, decoding, GPU
compositing and recording, all native on each platform anyway, and the part
the two phones share is already the core. A cross-platform layer would share
only the controls around the viewfinder, and put a bridge between them and
the camera. The app is designed as a proper camera app, with mockups to
judge before its code is written.

- ARKit capture: video, camera pose, intrinsics, person matte, depth.
- Displays the pairing QR.
- Metal compositor: camera frame + virtual layer, with the person in front of or
  behind content according to depth.
- Records the final video and, optionally, the raw layers for re-compositing.
- Output to a screen through AirPlay or HDMI.

### Later receivers

Because decode and compositing inputs come from the core, a Mac or PC receiver
with any camera, and network outputs for live streaming, can be added without
changing the plugins.

## Phases

### 0. Spikes (throwaway code, answers only)

Done in this order. Each one is a day-sized piece or smaller.

| # | Spike | Needs | Question | Pass mark |
|---|---|---|---|---|
| 1 | Extra camera | Quest | Can a second camera render the scene from an arbitrary pose with a correct transparent background, and what does it cost? | Clean alpha for opaque objects, particles and UI in URP; app holds its normal frame rate at 1080p, 30 fps |
| 2 | QR pose | Quest, iPhone showing a static QR image | How accurate is one reading of a QR on a phone screen that is held still? | Position within about 1 cm and tilt within about 1 degree at arm's length |
| 3 | Phone pose stream | Quest, bare ARKit app | Aligned from gravity plus a few QR positions, does a virtual object stay glued to the moving phone? | Fit error under 1 cm; object within about 1 cm at 2 m, over a 2 minute handheld take |
| 4 | First picture | Spikes 1 to 3 | Does pairing frames by timestamp give a registered composite? | Low-rate uncompressed frames overlaid on the phone's camera; static content does not swim when the phone moves |
| 5 | Hardware encode | Quest | What does real video encoding of the extra view cost? | 1080p, 30 fps encoded on the headset while the app holds its frame rate |

**Gate.** Spikes 1 to 5 pass, or a fallback is chosen and proven, before the
core is started.

**Decision, 2026-12-06: go.** The spikes did not all pass as first written,
and the design changed where they did not:

| Spike | Outcome | What changed |
|---|---|---|
| 1 Extra camera | Pass | Nothing |
| 2 QR pose | Fail: one reading is too noisy | Pairing uses several readings with the phone held still. Good to about 1 degree, in 5 to 7.5 s |
| 3 Phone pose stream | Partial: aligned to 1 to 2 cm, but a carried phone drifts 5 to 14 cm in five minutes | Two modes. The first release is the still mode; the moving mode comes later |
| 4 First picture | Partial: registered and steady, on a tripod and handheld for three minutes | The five minute handheld walk was not run. It stays open as a measurement, not a blocker |
| 5 Hardware encode | Pass | Nothing |

Controllers and printed markers, once listed as fallbacks, are out: no extra
hardware.

### 1. First release: Quest 3 + Unity + iPhone

In: the still mode. Pair once with the phone held still near the wearer, film
from a tripod or by hand around that spot, scan again to re-sync. Live
preview and recording on the phone. Content always drawn in front of the
camera image.

Not in: depth, sound, the moving mode, encoding without a copy, output to a
screen, other engines, headsets or phones, several phones at once. (Depth and sound were built
ahead of steps 7 and 8, on the user's word of 2026-12-13: phase 2, items 1
and 2, both done.)

The steps. Each ends with a check that can be shown, and the next one starts
when the check passes. [DESIGN.md](DESIGN.md) has the details for each.

| # | Step | Check | Needs |
|---|---|---|---|
| 1 | **Core, the portable part.** CMake project, C API, unit tests. Clock, pose history, alignment, control messages, video packets | Tests pass on the Mac. Replaying spike 5's `take1.jsonl` (now `core/tests/data/`) through the new solver gives the logged results: first heading -35.83 degrees, re-scan error 47.1 mm at 2.05 m, second heading -36.78 degrees. `replay.py` in that spike did this in Python to 0.0002 degrees and 0.01 mm; the C++ must agree within 0.01 degrees and 0.1 mm | Nothing |
| 2 | **Core, video.** The decoder for Apple, the encoder for Android, behind one interface each | On the Mac, all 90 frames of spike 5's `headset-stream.olv` (now `core/tests/data/`) decode. The Android library builds for arm64 | Nothing |
| 3 | **Core, the link, and stand-ins built on it.** A stand-in phone and a stand-in headset as command line tools, replacing the Python ones | The two talk to each other on the Mac. Each also talks to the spike 5 app on the real other device | Each device on the desk |
| 4 | **Unity package.** First the unknowns listed in DESIGN.md, then the package | A new, empty project with the package added and no scene changes builds an app that pairs with the spike 5 phone app and sends the picture. The bench is no worse than spike 5's table | Headset; the user for one pairing |
| 5 | **iPhone app.** Mockups of its screens first, then the app, with photos as well as video | It pairs with the Unity package's test app (the spike 5 headset app is off the headset since 2026-12-08), shows 30 pictures a second, its recording plays and a photo saves | Phone; the user for one pairing |
| 6 | **Together** | One take with the user. 30 frames a second, none lost. Content stays on a fast hand in every frame (proposed 2026-12-13, to be confirmed: within 2 cm at 1 m/s or faster). Pairing within 8 s. A re-scan 2 m from the pairing spot is within 5 cm. Judged by `tools/take.py` from both devices' take logs (`tools/` removed on 2026-12-15, on the user's word; DEVELOPING.md, "The take logs and the four numbers") | The user |
| 7 | **Protocol version 1**: version, key, losing and regaining the link | Kill either app during a take and start it again: the picture returns without a new scan. A phone on the network without the key cannot join. One phone at a time: pairing another replaces it | Both devices |
| 8 | **Installed, not coded.** | The package added by Git URL to a project that is not ours (one of Meta's samples) works with no edits. The README's three steps are true | The user |

Steps 4 and 5 do not depend on each other. Their parts that need no core
(the extra camera, packing and readback on one side; capture, the QR,
compositing and recording on the other) can be built while steps 1 to 3 are
under way, and bound to the core when its C API exists. The contract between
them is PROTOCOL.md, version 0, unchanged until step 7 except for optional
fields both sides ignore when unknown (the pairing in `ping`, 2026-12-13):
that is what lets each new part be tested against the spike 5 app on the
other device.

Step 5's check passed on 2026-12-13 (DESIGN.md, "iPhone app").

Step 6 is under way. Its first take (2026-12-13) passed two marks of four:
30 pictures a second and pairing in 6.8 s. It failed two: the hands were
drawn about 51 ms after the camera image under them, so a fast hand was
5 to 25 cm off, and the headset skipped drawing 11 of the phone's key
poses. The re-scan was done at 0.5 m, not 2 m, so it was not judged.
DESIGN.md, "Step 6's first take", has the numbers and the causes.

The fix for both is built (2026-12-13): a picture carries the moment it
shows, the headset draws one for each of the phone's key images, and the
phone matches by that moment and undoes its own turn. On the desk, with a
stand-in on the other side each time: 30 pictures a second, one for every
key image, each within 6.9 ms of its image.

Two takes with the fix followed the same evening (DESIGN.md, "Step 6's
takes with the fix"). In the last one, both recordings: 30.00 pictures a
second, none lost, none skipped; by the times, no hand over 2 cm at up to
3.7 m/s; pairing in 5.0 s. Three marks of four; the re-scan at 2 m is
still not done. The user's verdict: the hands are better and still off.
What is left is a steady 2 to 3 cm between the drawn hand and the real
one, there when the hand is at rest, so it is position, not time. Its
cause is not known: the lens-to-code distance for this phone, the heading
taken at pairing, or the headset's hand tracking. Next: the two re-scans
that tell them apart (phone on its side; from a metre away), then the fix
for whichever it is. Still to agree: the hand mark (matching leaves up to
half a headset frame, 6.9 ms, so 2 cm is reached at 2.9 m/s in the worst
frame).

**Decided by the user, 2026-12-13:** the offset is left for now, to come
back to. The next work is sound and depth (phase 2, items 1 and 2), ahead
of steps 7 and 8. Step 6 stays open meanwhile: the offset, the re-scan at
2 m and the hand mark.

**2026-12-15:** sound and depth are done (phase 2, items 1 and 2). Step 6
is still open, with the same three things, and one more: pairing took
20.9 s in the last take against the mark of 8 s (5.0 and 6.8 s before),
not looked into. The drawn hands are now out of the picture unless the
person filming chooses them, so the offset and the hand mark show only
when they are chosen. Proposed, for the user to decide: judge step 6
without the hand mark, and keep the offset as a known flaw of "Shown".
Next after step 6: steps 7 and 8.

**Step 7, 2026-12-15:** built (PROTOCOL.md, "Version 1"), on the user's
word, with encryption (their choice: encrypt in version 1). Tested on the
Mac: the core's tests (119, also under ASan and TSan), the stand-ins
against each other, the iPhone app's package tests (52), and both apps
build. On the devices the same day: a phone without the key cannot join,
and the headset comes back after a kill without a scan. The phone coming
back failed: its states were wrong and its loading mark could stay for
good (`docs/bugs/step7-coming-back.md`). Its states were built again (one
stage from the core, the headset saying which world it is lined up with
and whether it draws; PROTOCOL.md, "What the phone shows"). **The check
on the devices passed with that build (2026-12-15, 16:06):** the phone's
app closed and opened again showed the pictures at 2.04 s without a scan;
the headset's app closed and opened again, the pictures 0.8 s after its
hello; back from 3 s in the background, the pictures 1.4 s after the
return, twice; the code never showed. Not tried: the app opened in another
room and "Pair again" under the loading mark; a first pairing from the
code with this build; a longer time in the background; a headset that
drops its pairing (the bug page, "The take"). Several phones at once is
not in version 1 (the user, 2026-12-15): phase 2, item 6.

**Step 8, 2026-12-15: passed.** The package installs from a release, made
by a version tag (DEVELOPING.md, "Releasing the Unity package"), at
`https://github.com/danieloquelis/onlooker.git#upm/v0.1.0`. Added that way
to Meta's MR Utility Kit sample in Unity 6000.0, with no other change, it
built and worked: on the desk against the stand-in, and in one worn take
(pairing in 5.5 s, the sample's content in the shot). The README's three
steps are the ones that take followed. Found, not looked into: the sample
gave 29.6 pictures a second against the test app's 30.00 (DESIGN.md,
"Installed, not coded").

### 2. Quality

In this order:

1. Depth: the wearer and the room in front of content that is behind them.
   **Done (2026-12-15): two takes work.** A real hand before the cubes
   covers them and a cube before the arm covers it, at 29.5 and 29.96
   pictures a second. The rule, from the user (2026-12-14): depth decides
   which is in front. The headset sends its solid content's distances in
   a part of the frame that was empty; the phone shows a person in front
   only where its own depth is nearer by a margin; the rule and its
   numbers are in the core. It took five experiments and four failed
   takes, with two causes: the iPhone's decoder pads its rows, so the
   distances reached the rule as an image of nothing; and Meta's drawn
   hand is see-through but writes depth, so its distance took the
   cube's place. DESIGN.md, "Depth"; PROTOCOL.md, "Distances".

   The headset's drawn hands (the user, 2026-12-15, changing their rule
   of 2026-12-14 that they are never hidden): in the picture or not by a
   choice on the phone, out unless chosen. One take works. DESIGN.md,
   "The headset's drawn hands, out of the picture".

   Left open, none of it in the way of a take:
   - Depth is off unless chosen in the phone's Settings, and a change
     needs the app opened again.
   - The core's margin is 10 cm, chosen and too large. 2 cm, chosen in
     Settings, worked in both takes. It should become the core's, from a
     measurement.
   - The hand's edge against content is in steps: the phone's mask and
     depth are 256 by 192.
   - In URP the solid content's distances cost about 2.6 late frames a
     second.
   - Hands an app draws its own way are not known to the package and
     stay in the picture. URP and the core SDK's own hand prefab are not
     tested for hiding.
2. Sound: the app's own sound, from the headset, in the phone's recording
   (the user, 2026-12-13). **Done (2026-12-14).** The package takes it at
   the app's audio listener, the link carries it with its time, the phone
   writes it into the video file. The phone's Settings say where a
   recording's sound comes from: the headset, the phone's microphone, or
   both (the default; the user, 2026-12-14). The headset stamps a sound
   with the moment it is heard, so with both the app's sound is in the
   file once. Takes have it unbroken beside 30 pictures a second.
   DESIGN.md, "Sound".

   Left open: whether the sound is in step with the picture is not
   judged; headset alone and phone alone are tested on the Mac only.
3. The moving mode: correcting the phone's pose while it is carried.
4. Encoding on the headset without the copy through memory.
5. Saved layers for post-production, output to a screen.
6. Several phones at once, each filming from its own angle (the user,
   2026-12-15). Each phone shows its own code and gets its own key and
   alignment; all of them align to the one room anchor. The headset
   renders, copies and encodes one view per phone, and keeps a list of
   pairings. The protocol needs little or no change: each phone already
   has its own link. First, measure: the headset already runs at about
   25 frames a second with one phone against a stand-in, and two
   encodes at once on the Quest 3 are not measured. Not decided: how
   many phones.

Open measurement, to run at some point: one pairing, five minutes of walking
the phone round the whole room, the QR shown again at the end. It says how
much the moving mode is needed.

### 3. Head-locked devices

Meta Ray-Ban Display: the display feed as a floating panel anchored to the
glasses in the third-person shot. Works as a no-integration fallback for any
device that can cast its view.

### 4. More platforms

Unreal plugin, Pico and Android XR adapters, Lens Studio (only if Snap's built-in
Spectator Mode is not good enough), Android phone app, desktop receiver.

## Risks

- **Somebody else's app.** Everything so far ran in projects built for the
  spikes. Starting without a scene object, living next to the app's own Meta
  SDK set-up and its render settings are untested. Step 4 starts with these.
- **Alignment accuracy and drift.** Measured: about 1 degree after the quick
  pairing, which is 1.7 cm for each metre between the content and the pairing
  spot; a still phone holds to millimetres; a carried one drifts.
- **Headset performance.** Measured: the app holds 72 fps with the extra view
  encoded at 30 fps; in a scene near its budget, late frames go from about 1
  to about 2.5 a second. At 90 Hz the plain scene holds; at 120 Hz it loses
  about 4 frames a second, from the readback (DESIGN.md, "The extra view").
- **Alpha across render pipelines.** Post-processing can discard alpha. The
  package keeps post-processing and HDR off on its camera; a URP app with
  both on, and a renderer feature, gave a correct picture. An app effect that
  writes alpha 1 would not; untested.
- **Passthrough-specific shaders.** The two kinds of hole Meta documents work
  in the extra view. Depth API occlusion does not fit the phone's view;
  untested.
- **Meta API churn.** QR reading is Meta-specific; kept behind the adapter.

## Research note: zero-install path

An OpenXR API layer could, in principle, ask the engine for an extra view with no
plugin in the project at all. Whether Quest allows such layers and whether the
engines honour the request is unverified. Not on the roadmap until checked.

## Prior art

- Reality Mixer (iPhone, open source): same idea for VR, built on Meta's retired
  capture protocol.
- LIV: PC plus external camera, closed source.
- Microsoft Spectator View (HoloLens), Owlchemy Mobile Spectator, Snap Spectator
  Mode: phone as third-person camera with a shared reference point.
