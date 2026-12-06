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
  carries forward is the answer, recorded in `spikes/FINDINGS.md` with numbers.
- Each spike builds only on answers already in hand, so a failure costs one
  small piece, not the design.
- The C++ core starts only after the gate at the end of the spikes is passed.

## First target

- Headset: Meta Quest 3, Unity 6 (6000.0 LTS).
- Camera: iPhone 15 Pro (ARKit world tracking, LiDAR depth, person segmentation).
- Network: both on the same Wi-Fi.

## How it works

```
iPhone                                   Quest 3 (inside the developer's app)
------                                   -----------------------------------
shows QR (address + session key)  --->   plugin reads QR: connects, then matches
                                         a few QR positions to align the two
camera pose, 60 Hz, timestamped   --->   extra camera placed at that pose
                                         renders colour + alpha + depth
composited with the camera frame  <---   hardware-encoded video, each frame
that has the same timestamp              tagged with the pose timestamp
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

Pairing each virtual frame with the camera frame of the same timestamp is what
keeps a moving, handheld camera registered. The preview runs slightly behind
real life (expected 100 to 200 ms), which viewers do not notice.

## Components

### `core/` (C++17, C API)

- Session: pairing, handshake, protocol versioning.
- Clock sync between the two devices.
- Alignment maths: phone tracking space to headset tracking space, with
  sample averaging and re-alignment.
- Frame packing: colour, alpha and depth in one video frame.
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
- One settings page: on/off, resolution, frame rate, include in release builds.
- Headset-specific code (QR reading on Quest) is isolated in a small adapter so
  Pico and Android XR can be added without touching the rest.

### `apps/ios/` (Swift)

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
core is started. Fallbacks for alignment, in order: a printed marker both devices
can see, then touching a controller to the phone.

### 1. First release: Quest 3 + Unity + iPhone

Core library, Unity package, iPhone app. Live preview, recording, content always
drawn in front of the camera image.

### 2. Quality

Depth occlusion (person and room), drift correction, saved layers for
post-production, zero-copy encoding on the headset, output to a screen.

### 3. Head-locked devices

Meta Ray-Ban Display: the display feed as a floating panel anchored to the
glasses in the third-person shot. Works as a no-integration fallback for any
device that can cast its view.

### 4. More platforms

Unreal plugin, Pico and Android XR adapters, Lens Studio (only if Snap's built-in
Spectator Mode is not good enough), Android phone app, desktop receiver.

## Risks

- **Alignment accuracy and drift.** Biggest unknown; first spike.
- **Headset performance.** An extra camera roughly adds a third eye. Mitigated by
  resolution and frame-rate settings, and by running only while a camera is paired.
- **Alpha across render pipelines.** Post-processing can discard alpha.
- **Passthrough-specific shaders.** Materials that punch holes for passthrough
  need checking in the extra view.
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
