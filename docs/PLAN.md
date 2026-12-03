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
shows QR (address + session key)  --->   plugin reads QR: pairs and gets the
                                         phone's position from the same scan
camera pose, 60 Hz, timestamped   --->   extra camera placed at that pose
                                         renders colour + alpha + depth
composited with the camera frame  <---   hardware-encoded video, each frame
that has the same timestamp              tagged with the pose timestamp
        |
        +--> preview, recording, AirPlay / HDMI to a screen
```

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
  QR tracking.

Bindings: C# (Unity), Swift (iPhone app). Later: Unreal, Kotlin.

### `plugins/unity/` (Unity package)

- Installed by Git URL in the Package Manager.
- Starts itself at launch in development builds. No prefab, no component.
- A build step adds the Android permissions it needs.
- Creates the extra camera, copies the main camera's settings, renders with a
  transparent background, hands the texture to the core.
- One settings page: on/off, resolution, frame rate, include in release builds.
- Headset-specific code (QR tracking on Quest) is isolated in a small adapter so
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
| 2 | QR pose | Quest, iPhone showing a static QR image | How accurately does the headset locate a QR on a phone screen? | A virtual outline drawn on the phone stays within about 1 cm at arm's length |
| 3 | Phone pose stream | Quest, bare ARKit app | Once aligned, does a virtual object stay glued to the moving phone? | Within about 1 cm at 2 m, over a 2 minute handheld take |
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
- **Meta API churn.** QR tracking is Meta-specific; kept behind the adapter.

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
