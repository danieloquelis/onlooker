# Onlooker: roadmap

## Goal

Film someone wearing an XR device with an ordinary camera and get a video
that shows the digital content in the shot, from the camera's point of
view, in real time. Open source, one tool across devices.

## Principles

1. **Plugged in, not coded in.** Installing the plugin is the whole
   integration. No scene edits, no scripts, no changes to app logic.
2. **The app renders itself.** The host engine draws the extra view, so
   shaders, particles and UI look exactly as they do in the headset. We do
   not build a renderer.
3. **Portable core.** Everything that is not engine- or OS-specific lives
   in one C++ library with a C API. Each platform gets a thin wrapper.
4. **Open protocol.** The wire format between device and camera is
   documented and versioned so anyone can add a platform
   ([PROTOCOL.md](PROTOCOL.md)).
5. **Real time first.** The composite is visible while filming.
   Post-production quality comes later, from the same recorded layers.
6. **Prove, then build.** Anything not yet measured gets the smallest
   experiment that gives a number, with a pass mark written down before it
   runs, and only then a design.

## Version 0.1

Meta Quest 3 with Unity (6000.0 or newer, URP or the built-in pipeline),
filmed by an iPhone 15 Pro, both on the same Wi-Fi.

- The still mode: pair once with the phone held still near the wearer,
  film from a tripod or by hand around that spot, show the code again to
  re-sync.
- Live preview, recording with sound, and photos on the phone.
- Coming back after either app restarts, without a new scan.
- An encrypted link, keyed by the QR code.
- People in front of content that is behind them, by depth (a choice in
  the phone's Settings).
- The headset's drawn hands out of the picture unless chosen.
- The Unity package installs by Git URL and needs no edits to the app.

### Known limitations

- Still mode only: a phone carried around drifts from its pairing; show
  the code again to re-sync.
- One phone at a time.
- iPhones from the 15 Pro on (`PhoneProfile.swift`), from Apple's
  drawings; only the iPhone 15 Pro is checked on the phone. Not the
  iPhone Duo.
- One headset: the Quest 3 (its tracker profile, `core/src/profile.hpp`),
  in apps that use Meta's `OVRCameraRig`.
- Sound is Unity's own audio only, not FMOD or Wwise.
- Hands an app draws its own way stay in the picture.
- Depth needs a phone with the LiDAR sensor; changing it needs the phone's
  app opened again. The picture is one layer, so a drawn hand over content
  a real hand covers is not shown.
- IPv4 only. The core's link does not build for Windows.

## Next

In this order:

1. **The iPhone app in TestFlight, then the App Store.**
2. **The Android phone app.** Kotlin and Compose. First an experiment on
   the chosen phone: how well ARCore tracks, how exactly the camera stamps
   its frames, and what depth it gives. The alignment's numbers were
   measured with ARKit.
3. **The moving mode:** correcting the phone's pose while it is carried,
   from its depth sensor, its camera and the headset's data. How is not
   settled.
4. **Encoding on the headset without the copy through memory:** hand the
   GPU image to the encoder directly.
5. **Saved layers** for post-production, and **output to a screen**
   (AirPlay or HDMI).
6. **Several phones at once**, each filming from its own angle. Each phone
   shows its own code and gets its own key and alignment; all of them align
   to the one room anchor. The headset renders, copies and encodes one view
   per phone. Two encodes at once on the Quest 3 are not measured yet.
7. **Each iPhone model checked on the phone**, as the iPhone 15 Pro is,
   and the iPhone Duo.

### Later

- **Head-locked devices.** Meta Ray-Ban Display: the display feed as a
  floating panel anchored to the glasses in the third-person shot.
- **More platforms.** Unreal plugin, Pico and Android XR adapters, a
  desktop receiver.
- **Zero install.** An OpenXR API layer could, in principle, ask the
  engine for an extra view with no plugin in the project. Whether Quest
  allows such layers is not checked.

## Prior art

- Reality Mixer (iPhone, open source): same idea for VR, built on Meta's
  retired capture protocol.
- LIV: PC plus external camera, closed source.
- Microsoft Spectator View (HoloLens), Owlchemy Mobile Spectator, Snap
  Spectator Mode: phone as third-person camera with a shared reference
  point.
